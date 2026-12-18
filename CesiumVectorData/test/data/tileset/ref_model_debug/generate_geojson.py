#!/usr/bin/env python3
import json
import math
from pathlib import Path
from pyproj import Proj, Transformer

#
#  Center of dataset
#
# Hawaii
#center_longitude = -155.67944
#center_latitude = 19.92389

# Stockton, CA
center_longitude = -121.2910583
center_latitude = 37.9566898

# Fiji
#center_longitude = -179.93000
#center_latitude = -16.74361

# Borneo
#center_longitude = 115
#center_latitude = 0

# Himalaya
#center_longitude = 92.4057171
#center_latitude =27.8199528


min_longitude = 180
min_latitude = 90
max_longitude = -180
max_latitude = -90

def get_utm_epsg(latitude, longitude):
    """
    Calculate the appropriate UTM EPSG code for a given latitude and longitude.
    """
    # Calculate the UTM zone number
    utm_zone = math.floor((longitude + 180) / 6) + 1

    # Determine if the location is in the northern or southern hemisphere
    if latitude >= 0:
        epsg_code = 32600 + utm_zone  # Northern Hemisphere
    else:
        epsg_code = 32700 + utm_zone  # Southern Hemisphere

    return epsg_code

def getLongLatWithOffset(longitude, latitude, offsetEast, offsetNorth):
    """
    Calculate the latitude and longitude for a known point with offset in meters
    """
    # Get local UTM zone
    utm = "EPSG:" + str(get_utm_epsg(latitude, longitude))
    # Define the transformer for geographic to projected (e.g., UTM)
    transformer_to_proj = Transformer.from_crs("EPSG:4326", utm, always_xy=True)  # WGS84 to UTM Zone
    transformer_to_geo = Transformer.from_crs(utm, "EPSG:4326", always_xy=True)  # UTM Zone back to WGS84

    # Transform the geographic coordinates to the projected coordinate system
    x_proj, y_proj = transformer_to_proj.transform(longitude, latitude)

    # Add an offset in meters (e.g., 100 meters east and 50 meters north)
    x_proj_new = x_proj + offsetEast  # Offset east
    y_proj_new = y_proj + offsetNorth   # Offset north

    # Transform the updated projected coordinates back to geographic coordinates
    longitude_new, latitude_new = transformer_to_geo.transform(x_proj_new, y_proj_new)
    return [longitude_new, latitude_new]

def generatePointFeature(long, lat, value, label):
    global min_longitude
    global min_latitude
    global max_longitude
    global max_latitude
    min_longitude= min(min_longitude, long)
    min_latitude = min(min_latitude, lat)
    max_longitude = max(max_longitude, long)
    max_latitude= max(max_latitude, lat)

    feature = {}
    feature['type'] = 'Feature'
    geometry = {}
    geometry['type'] = 'Point'
    geometry["coordinates"] = [long, lat]
    feature['geometry'] = geometry
    properties = {}
    properties[label] = value
    properties['model'] = 'models/axis.glb'
    feature['properties'] = properties
    return feature

def getLabelFromId(id):
    match id:
        case 0:
            return 'ROT_CCW_X'
        case 1:
            return 'ROT_CCW_Y'
        case 2:
            return 'ROT_CCW_Z'
        case 3:
            return 'ROT_CW_X'
        case 4:
            return 'ROT_CW_Y'
        case 5:
            return 'ROT_CW_Z'
        case 6:
            return 'SCALE_X'
        case 7:
            return 'SCALE_Y'
        case 8:
            return 'SCALE_Z'
        

def getSemanticFromId(id):
    match id:
        case 0:
            return 'MODEL_ROTATION_X_CCW'
        case 1:
            return 'MODEL_ROTATION_Y_CCW'
        case 2:
            return 'MODEL_ROTATION_Z_CCW'
        case 3:
            return 'MODEL_ROTATION_X_CW'
        case 4:
            return 'MODEL_ROTATION_Y_CW'
        case 5:
            return 'MODEL_ROTATION_Z_CW'
        case 6:
            return 'MODEL_SCALE_X'
        case 7:
            return 'MODEL_SCALE_Y'
        case 8:
            return 'MODEL_SCALE_Z'
        
def getDescriptionFromId(id):
    match id:
        case 0:
            return 'Counter-clockwise rotation around local ENU X-axis in degrees'
        case 1:
            return 'Counter-clockwise rotation around local ENU Y-axis in degrees'
        case 2:
            return 'Counter-clockwise rotation around local ENU Z-axis in degrees'
        case 3:
            return 'Clockwise rotation around local ENU X-axis in degrees'
        case 4:
            return 'Clockwise rotation around local ENU y-axis in degrees'
        case 5:
            return 'Clockwise rotation around local ENU z-axis in degrees'
        case 6:
            return 'Scale factor along local ENU x-axis direction'
        case 7:
            return 'Scale factor along local ENU y-axis direction'
        case 8:
            return 'Scale factor along local ENU z-axis direction'
        
def getDefaultFromId(id):
    match id:
        case 0:
            return 0.0
        case 1:
            return 0.0
        case 2:
            return 0.0
        case 3:
            return 0.0
        case 4:
            return 0.0
        case 5:
            return 0.0
        case 6:
            return 1.0
        case 7:
            return 1.0
        case 8:
            return 1.0
        


def createGeoJson(filename):
    dataset = {}
    dataset['type'] = 'FeatureCollection'
    dataset['features'] = []
    offsetEast = 0
    for labelId in range(0, 9):
        offsetEast = labelId * 5
        label = getLabelFromId(labelId)
        for value in range(0, 35+1, 5):
            scaledValue = value
            if labelId > 5:
                scaledValue = value / 35
            else:
                scaledValue = math.radians(value)
            [longitude, latitude] = getLongLatWithOffset(center_longitude, center_latitude, offsetEast, value)
            dataset['features'].append(generatePointFeature(longitude, latitude, scaledValue, label))

    #json_formatted_str = json.dumps(dataset, indent=2)
    #print(json_formatted_str)

    with open(filename, 'w', encoding='utf-8') as f:
        json.dump(dataset, f, indent=2)

def createAsset():
    asset = {}
    asset['title'] = 'Referenced models debug example'
    asset['version'] = '1.1'
    return asset

def createSchema():
    schema = {}
    schema['id'] = 'ExampleSchema'

    properties = {}
    
    contentType = {}
    contentType['default'] = 'MESH'
    contentType['name'] = 'Content Type'
    contentType['optional'] = True
    contentType['type'] = 'STRING'
    properties['content_type'] = contentType

    geometryModel = {}
    geometryModel['default'] = 'SURFACE'
    geometryModel['name'] = 'Geometry Model'
    geometryModel['optional'] = True
    geometryModel['type'] = 'STRING'
    properties['geometry_model'] = geometryModel

    name = {}
    name['name'] = 'Name of dataset'
    name['optional'] = True
    name['type'] = 'STRING'
    properties['name'] = name

    wffSchema = {}
    wffSchema['name'] = 'WFF Schema identifier'
    wffSchema['optional'] = True
    wffSchema['type'] = 'STRING'
    properties['schema'] = wffSchema

    wffVersion = {}
    wffVersion['name'] = 'WFF Schema version'
    wffVersion['default'] = '1.7.0'
    wffVersion['optional'] = False
    wffVersion['type'] = 'STRING'
    properties['wff_version'] = wffVersion
    
    tileset = {}
    tileset['properties'] = properties

    classes = {}
    classes['tileset'] = tileset

    schema['classes'] = classes

    return schema

def createMetadata(schemaFile):
    metadata = {}
    metadata['class'] = 'tileset'
    properties = {}
    properties['content_type'] = 'VECTOR'
    properties['geometry_model'] = 'OBJECTS'
    properties['name'] = 'Axis objects'
    properties['schema'] = 'wff/17'
    properties['wff_version'] = '1.7.0'
    metadata['properties'] = properties

    geojsonContent = {}
    geojsonContent['propertiesSchemaUri'] = str(schemaFile)
    extensions = {}
    extensions['MAXAR_content_geojson'] = geojsonContent
    metadata['extensions'] = extensions
    return metadata  

def createBoundingVolume():
    boundingVolume = {}
    boundingVolume['region'] = [math.radians(min_longitude), math.radians(min_latitude),math.radians(max_longitude), math.radians(max_latitude), 0, 100]
    return boundingVolume

def createRoot(geojsonFile):
    root = {}
    child = {}
    child['boundingVolume'] = createBoundingVolume()
    content = {}
    content['uri'] = str(geojsonFile)
    child['content'] = content
    child['geometricError'] = 0.0
    child['refine'] = 'add'
    children = [child]
    root['boundingVolume'] = createBoundingVolume()
    root['children'] = children
    root['geometricError'] = 0.0
    return root


def createTileset(tilesetFile, geojsonFile, schemaFile):
    tileset = {}
    tileset['asset'] = createAsset()
    tileset['schema'] = createSchema()
    tileset['metadata'] = createMetadata(schemaFile)
    
    extensions = {}
    extensions['MAXAR_content_geojson'] = {}
    tileset['extensions'] = extensions

    tileset['extensionsRequired'] = ['MAXAR_content_geojson' ]
    tileset['extensionsUsed'] = ['MAXAR_content_geojson' ]

    tileset['geometricError'] = 0.0
    tileset['root'] = createRoot(geojsonFile)
    #json_formatted_str = json.dumps(tileset, indent=2)
    #print(json_formatted_str)
    with open(tilesetFile, 'w', encoding='utf-8') as f:
        json.dump(tileset, f, indent=2)

def createModelProperty():
    prop = {}
    prop['id'] = 'model'
    prop['type'] = 'String'
    prop['description'] = 'Uri to model'
    prop['semantic'] = 'MODEL_URI'
    return prop
    
def createModelPropertyLabel(id):
    prop = {}
    prop['id'] = getLabelFromId(id)
    prop['type'] = 'Float'
    prop['description'] =  getDescriptionFromId(id)
    prop['semantic'] = getSemanticFromId(id)
    prop['default'] = getDefaultFromId(id)
    if id  < 6:
        prop['unit'] = 'rad'
    return prop

def createGeoJsonSchema(schemaFile):
    schema = {}
    schema['name'] = 'Debug schema'
    schema['semantic'] = 'UNKNOWN'

    geometry = {}
    geometry['type'] = 'Point'
    geometry['dimensions'] = 3
    schema['geometry'] = geometry

    properties = []
    schema['properties'] = properties
    schema['properties'].append(createModelProperty())

    for labelId in range(0, 9):
         schema['properties'].append(createModelPropertyLabel(labelId))

    #json_formatted_str = json.dumps(schema, indent=2)
    #print(json_formatted_str)
    with open(schemaFile, 'w', encoding='utf-8') as f:
        json.dump(schema, f, indent=2)

if __name__ == '__main__':
    geojsonFile = Path('debug.geojson')
    tilesetFile = Path('tileset.json')
    schemaFile = Path('schema.json')
    createGeoJson(geojsonFile)
    createTileset(tilesetFile, geojsonFile, schemaFile)
    createGeoJsonSchema(schemaFile)
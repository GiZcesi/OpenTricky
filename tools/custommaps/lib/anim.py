import struct
def anim_extent(d,a):
    cnt,start=struct.unpack_from('<II',d,a+28); offs=struct.unpack_from(f'<{cnt}I',d,a+36) if cnt else ()
    end=36+4*cnt
    for o in offs:
        mc,mo=struct.unpack_from('<II',d,a+o); end=max(end,o+mo+24*mc if mo else o+8+24*mc)
    return end

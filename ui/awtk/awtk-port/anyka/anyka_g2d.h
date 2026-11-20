void set_tde_layer( struct ak_tde_layer *p_tde_layer, unsigned short lw, unsigned short lh,
                   unsigned short x, unsigned short y, unsigned short w, unsigned short h,
                   unsigned int p, enum ak_gp_format f );
int dump_file( char *pc_file, void *pv_addr, int i_size );

int color_ak2awtk( int i_color_awtk );
// 7.2.2, 7.6, 10.4.2: whole copies keep every member exactly, whatever its
// width, with x and z: of an array, of one element, and nonblocking.
module t;
  struct {
    bit   [3:0]  n;
    real         r;
    logic [7:0]  z;
    logic [32:0] w;
    byte         k;
  } a[2], b[2], v;

  initial begin
    a[0].n = 4'd1;
    a[0].r = 1.5;
    a[0].z = 8'b1z0x01z0;
    a[0].w = {1'bz, 32'h89abcdef};
    a[0].k = 8'h11;
    a[1].n = 4'd2;
    a[1].r = -2.25;
    a[1].z = 8'b0101xxzz;
    a[1].w = 33'h1xxxxxxx5;
    a[1].k = 8'h22;
    b = a;
    v = a[1];
    v.n = v.n + 4'd1;
    v.r = v.r * 2.0;
    b[0] <= a[1];
    a[1].n = 4'd0;
    a[1].r = 0.0;
    a[1].z = 8'h00;
    a[1].w = 33'h0;
    a[1].k = 8'h00;
    $display("array 0 %h %0.2f %b %h %h", b[0].n, b[0].r, b[0].z, b[0].w, b[0].k);
    $display("array 1 %h %0.2f %b %h %h", b[1].n, b[1].r, b[1].z, b[1].w, b[1].k);
    $display("element %h %0.2f %b %h %h", v.n, v.r, v.z, v.w, v.k);
    #1;
    $display("nonblocking %h %0.2f %b %h %h", b[0].n, b[0].r, b[0].z, b[0].w, b[0].k);
  end
endmodule

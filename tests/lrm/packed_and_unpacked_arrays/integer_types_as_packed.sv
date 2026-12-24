module top;
  byte c;
  shortint s;
  integer g;
  time t;
  int arr [2];
  initial begin
    c = 8'h81;
    $display("byte %b %b %b", c[7], c[6], c[0]);
    c[7] = 1'b0;
    $display("byte %0d", c);
    s = 16'h12F4;
    $display("shortint %h", s[15:8]);
    g = 'x;
    g[3:0] = 4'b01z0;
    $display("integer %b", g[4:0]);
    t = 64'h8000_0000_0000_0001;
    $display("time %h %b", t[63:60], t[63]);
    arr[1] = 32'hA1B2C3D4;
    $display("int element %h", arr[1][31:24]);
  end
endmodule

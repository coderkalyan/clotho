// A port can be an unpacked array, of nets or of variables.
module rotate(input wire logic [3:0] a [0:2], output logic [3:0] y [0:2]);
  assign y[0] = a[2];
  assign y[1] = a[0];
  assign y[2] = a[1];
endmodule

module top;
  logic [3:0] src [0:2];
  logic [3:0] dst [0:2];
  rotate u(src, dst);
  initial begin
    src[0] = 4'h1;
    src[1] = 4'h2;
    src[2] = 4'h3;
    #1;
    $display("%h %h %h", dst[0], dst[1], dst[2]);
  end
endmodule

// 20.9, 10.3.2: a continuous assignment follows changes of the vector, of the
// control bit, and of one element of an unpacked argument.
module top;
  logic [3:0] v;
  logic c;
  logic [3:0] m [2];
  int n, k;
  assign n = $countbits(v, c);
  assign k = $countones(m);
  initial begin
    v = 4'b110x;
    c = 1'b1;
    m[0] = 4'b0000;
    m[1] = 4'b0000;
    #1 $display("start %0d %0d", n, k);
    c = 1'bx;
    #1 $display("control changed %0d", n);
    v = 4'bxxx0;
    #1 $display("vector changed %0d", n);
    m[1] = 4'b0111;
    #1 $display("element changed %0d", k);
  end
endmodule

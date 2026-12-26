// LRM 9.4.5, 11.5.1: a delayed update of bits at an index known only at run time. The index is that
// of the moment the statement executed (10.4.2).
module top;
  logic [4095:0] w = '0;
  int  i = 3000;
  logic [511:0] u = '0;
  event e;

  initial begin
    w[i +: 16] <= #2 16'hbeef;
    w[i + 8 +: 16] <= @(e) 16'h12x4;
    i = 5;
    w[i +: 4] <= 4'b1z10;
    #1 $display("%b %h", w[5 +: 4], w[3000 +: 32]);
    #1 $display("%h", w[3000 +: 32]);
    #0 $display("%h", w[3000 +: 32]);
    -> e;
    #1 $display("%h", w[3000 +: 32]);
    i = 4090;
    w[i +: 16] <= #1 '1;
    #2 $display("%b", w[4095:4080]);

    // Against a plain update of the same bits.
    i = 3;
    u[i] <= #1 1;
    i = 5;
    #1 u <= '0;
    u[i] <= 1;
    #1 $display("%h", u[7:0]);
  end
endmodule

// 10.6.2, 28.16: on a vector net with a delay, a delayed change lands on the free bits
// only. Releasing a select gives those bits the drivers' value at once and leaves the
// change of the other bits pending.
module top;
  logic [3:0] d = 4'b0000;
  wire [3:0] #5 s;
  wire [3:0] #10 t;

  assign s = d;
  assign t = d;

  initial begin
    #11 force s[0] = 1'bz;       // 11
    force s[3:2] = 2'b0z;
    force t[1] = 1'b0;
    force t[3:2] = 2'b0z;
    #1 d = 4'b1111;              // 12: bit 1 of s changes at 17, bit 0 of t at 22.
    #3 release t[1];             // 15
    $display("bit released during the delay: %b", t);
    #1 $display("change pending on the free bit: %b", s);
    #1 release t[3:2];           // 17
    $display("part released during the delay: %b", t);
    #1 $display("change landed on the free bit: %b", s);
    release s[0];                // 18
    $display("bit released after the delay: %b", s);
    release s[3:2];
    $display("part released after the delay: %b", s);
    #5 $display("change landed after the releases: %b", t);
  end
endmodule

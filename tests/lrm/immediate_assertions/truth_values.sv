// 16.3, 12.4: 0, x and z are false and make the assertion fail; a nonzero value is true, whichever bit is
// set and whatever the type. 11.6.1: the operand is self-determined, so a 4-bit sum stays 4 bits wide.
module top;
  logic [3:0] v;
  logic [127:0] w;
  real r;
  logic [3:0] a = 4'd15;
  logic [3:0] b = 4'd1;
  initial begin
    v = 4'b0000;
    assert (v) $display("0000 pass"); else $display("0000 fail");
    v = 4'bxxxx;
    assert (v) $display("xxxx pass"); else $display("xxxx fail");
    v = 4'bzzzz;
    assert (v) $display("zzzz pass"); else $display("zzzz fail");
    v = 4'b00x0;
    assert (v) $display("00x0 pass"); else $display("00x0 fail");
    v = 4'b1000;
    assert (v) $display("1000 pass"); else $display("1000 fail");
    v = 4'b1x00;
    assert (v) $display("1x00 pass"); else $display("1x00 fail");
    w = 128'b0;
    w[100] = 1'b1;
    assert (w) $display("bit 100 is 1: pass"); else $display("bit 100 is 1: fail");
    w[100] = 1'bx;
    assert (w) $display("bit 100 is x: pass"); else $display("bit 100 is x: fail");
    r = 0.25;
    assert (r) $display("0.25 pass"); else $display("0.25 fail");
    r = 0.0;
    assert (r) $display("0.0 pass"); else $display("0.0 fail");
    assert (a + b) $display("15 + 1 pass"); else $display("15 + 1 fail");
  end
endmodule

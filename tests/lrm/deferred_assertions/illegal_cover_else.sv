// 16.4, Syntax 16-2: a deferred cover has a pass statement only, no else clause.
module top;
  bit a;
  bit seen;
  initial begin
    #1 a = 1;
    a1: assert #0 (a) $display("a1 pass"); else $display("a1 fail");
    #1 a = 0;
    a2: assert #0 (a) $display("a2 pass"); else $display("a2 fail");
    #1 a = 1;
    c1: cover #0 (a) $display("c1 covered"); else $display("c1 missed");
    #1 $display("seen=%0d", seen);
    $finish;
  end
endmodule

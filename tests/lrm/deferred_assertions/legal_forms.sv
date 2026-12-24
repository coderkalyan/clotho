// 16.4: the legal forms of which illegal_* change one line each.
module top;
  bit a;
  bit seen;
  initial begin
    #1 a = 1;
    a1: assert #0 (a) $display("a1 pass"); else $display("a1 fail");
    #1 a = 0;
    a2: assert #0 (a) $display("a2 pass"); else $display("a2 fail");
    #1 a = 1;
    c1: cover #0 (a) $display("c1 covered");
    #1 $display("seen=%0d", seen);
    $finish;
  end
endmodule

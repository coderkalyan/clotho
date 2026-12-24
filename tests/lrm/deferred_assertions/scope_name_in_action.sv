// 16.3, 16.4.3: %m in the action names the labeled assertion, although the call is made later
// and outside the process.
module leaf(input logic ok);
  a1: assert #0 (ok) else $display("%m");
endmodule
module top;
  logic ok1 = 1, ok2 = 1;
  leaf u1(ok1);
  leaf u2(ok2);
  initial begin : main
    #1 ok2 = 0;
    #1 ok1 = 0;
    #1;
    a2: assert #0 (0) else $display("%m");
    #1 $finish;
  end
endmodule

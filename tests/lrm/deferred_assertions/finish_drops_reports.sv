// 16.4.1, 20.2: reports still pending when $finish is called do not mature.
module top;
  initial begin
    #1;
    a1: assert #0 (0) else $display("a1 report");
    a2: assert final (0) else $display("a2 report");
    $display("finishing");
    $finish;
  end
endmodule

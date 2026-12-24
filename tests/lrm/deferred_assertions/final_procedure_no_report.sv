// 16.4, 9.2.3: a report is a later event of the time step, and no scheduled event executes
// after the final procedures. An assertion in a final procedure therefore reports nothing.
module top;
  initial #1 $finish;
  final begin
    a1: assert #0 (0) else $display("a1 report");
    a2: assert final (0) else $display("a2 report");
    $display("final procedure");
  end
endmodule

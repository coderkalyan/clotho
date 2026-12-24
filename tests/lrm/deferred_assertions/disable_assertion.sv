// 16.4.4: disabling an assertion cancels all of its pending reports, observed or final, and
// those of no other assertion of the process.
module top;
  initial begin
    #1;
    repeat (2)
      a1: assert #0 (0) else $display("a1 report");
    a2: assert #0 (0) else $display("a2 report");
    a3: assert final (0) else $display("a3 report");
    disable a1;
    disable a3;
    $display("disabled");
    #1 $finish;
  end
endmodule

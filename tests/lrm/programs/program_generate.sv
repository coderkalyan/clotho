// 24.3 (Syntax 24-1): a program may contain loop and conditional generate
// constructs.
module top;
endmodule

program p;
  localparam N = 2;
  for (genvar i = 0; i < N; i++) begin : g
    initial #(i + 1) $display("loop %0d", i);
  end
  if (N == 2) begin : two
    initial #3 $display("if branch");
  end else begin : other
    initial #3 $display("else branch");
  end
endprogram

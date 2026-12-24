// 20.10.1: only calls that remain after generate expansion are executed.
module top;
  parameter int N = 4;
  if (N != 4) $error("if branch");
  if (N == 4) begin : taken
  end
  else $fatal(1, "else branch");
  case (N)
    3: $error("case item");
    4: begin : item
    end
    default: $error("case default");
  endcase
  for (genvar i = 0; i < 4; i++) begin : loop
    if (i > 3) $error("i is %0d", i);
  end
  for (genvar j = 4; j < N; j++) begin : empty
    $error("j is %0d", j);
  end
  initial $display("simulated");
endmodule

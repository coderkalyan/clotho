// 18.16: each weight expression is evaluated at most once.
module top;
  int evaluations[3];
  int again, x;

  function int weight(int i);
    evaluations[i]++;
    return i + 1;
  endfunction

  initial begin
    repeat (20) begin
      for (int i = 0; i < 3; i++)
        evaluations[i] = 0;
      randcase
        weight(0) : x = 0;
        weight(1) : x = 1;
        weight(2) : x = 2;
      endcase
      for (int i = 0; i < 3; i++)
        if (evaluations[i] > 1)
          again++;
    end
    $display("weights evaluated again: %0d", again);
  end
endmodule

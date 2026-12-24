// 12.8: return can only be used in a subroutine, so it cannot leave a loop in
// an initial procedure.
module t;
  int i;

  initial begin
    for (i = 0; i < 5; i++)
      if (i == 2) return;
    $display("%0d", i);
  end
endmodule

module test;
  typedef union tagged packed { int A; int B; } u_t;
  u_t v = tagged A 5;
  int y;

  always_comb begin
    y = 0;
    case (v) matches
      tagged A .x : y = x;
      tagged B .x : y = -x;
    endcase
  end

  initial begin
    #1 $display("%0d", y);
    v = tagged B 5;
    #1 $display("%0d", y);
    v = tagged B 7;
    #1 $display("%0d", y);
  end
endmodule

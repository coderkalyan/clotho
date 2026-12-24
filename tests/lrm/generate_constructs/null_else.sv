// 27.5: an else with a null block closes the inner if, so the next else belongs to the outer one.
module m #(parameter A = 0, B = 0, T = 0);
  if (A == 1)
    if (B == 1) begin : u
      initial #T $display("%0d %0d then", A, B);
    end
    else ;
  else begin : u
    initial #T $display("%0d %0d outer else", A, B);
  end
endmodule

module top;
  m #(0, 0, 1) a();
  m #(0, 1, 2) b();
  m #(1, 0, 3) c();
  m #(1, 1, 4) d();
endmodule

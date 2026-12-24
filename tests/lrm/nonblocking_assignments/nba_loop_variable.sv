// 10.4.2, 6.21: a variable declared by a for loop is automatic.
module top;
  initial begin
    for (int i = 0; i < 2; i++) begin
      i <= 1;
    end
  end
endmodule

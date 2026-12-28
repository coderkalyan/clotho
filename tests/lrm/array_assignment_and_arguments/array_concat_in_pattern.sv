// 10.10.3: an item of an assignment pattern can be an unpacked array concatenation, here a row of a jagged array.
module top;
  typedef int T_QI [$];
  T_QI jagged [$] = '{ {1}, T_QI'{2, 3, 4}, {5, 6} };
  initial begin
    for (int i = 0; i < jagged.size(); i++) begin
      $write("%0d:", jagged[i].size());
      for (int j = 0; j < jagged[i].size(); j++) $write(" %0d", jagged[i][j]);
      $write("\n");
    end
  end
endmodule

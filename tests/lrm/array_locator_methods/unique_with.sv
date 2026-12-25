// unique with an expression returns one element, not the value, for each expression value (7.12.1).
module top;
  int q[$] = '{11, 22, 31};
  int r[$];
  int ones, twos;
  initial begin
    r = q.unique(x) with (x % 10);
    foreach (r[i]) begin
      if (r[i] == 11 || r[i] == 31) ones++;
      if (r[i] == 22) twos++;
    end
    $display("size %0d", r.size());
    $display("11 or 31: %0d", ones);
    $display("22: %0d", twos);
  end
endmodule

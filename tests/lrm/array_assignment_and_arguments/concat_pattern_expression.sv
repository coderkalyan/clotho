module top;
  typedef int three_t [1:3];
  three_t a3;
  int a9 [1:9];
  initial begin
    a3 = '{1, 2, 3};
    a9 = {a3, 4, three_t'{5, 6, 7}, 8, 9};
    foreach (a9[i])
      $write("%0d;", a9[i]);
    $write("\n");
    $finish;
  end
endmodule

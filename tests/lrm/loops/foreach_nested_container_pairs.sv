// 12.7.3: the inner loop covers the row of the current outer index, for pairs of
// dynamically sized dimensions.
module t;
  int aa [string][string];
  int qq [$][$];
  int ad [string][];

  initial begin
    aa["a"]["x"] = 1;
    aa["a"]["y"] = 2;
    aa["b"]["z"] = 3;
    foreach (aa[i, j]) $display("aa %s %s %0d", i, j, aa[i][j]);
    qq = '{'{7, 8}, '{9}};
    foreach (qq[i, j]) $display("qq %0d %0d %0d", i, j, qq[i][j]);
    ad["k"] = new[2];
    ad["k"][1] = 5;
    foreach (ad[i, j]) $display("ad %s %0d %0d", i, j, ad[i][j]);
  end
endmodule

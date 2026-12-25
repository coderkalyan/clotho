// 12.7.3: the inner loop covers the elements of the current row, whatever the
// sizes of the other rows.
module t;
  int j [][];

  initial begin
    j = new[3];
    j[0] = new[1];
    j[2] = new[2];
    foreach (j[r, c]) $display("%0d %0d", r, c);
  end
endmodule

// 7.5, Table 6-7: chandle elements are null when new.
module test;
  chandle c[];
  initial begin
    c = new[2];
    $display("%0d %b %b", c.size(), c[0] == null, c[1] == null);
  end
endmodule

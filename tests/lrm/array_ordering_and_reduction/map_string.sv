// 7.12.5: the with expression, and so the result's elements, may be of a nonintegral type.
module top;
  string names[3] = '{"zero", "one", "two"};
  int a[] = '{2, 0, 1};
  string r[];
  initial begin
    r = a.map(x) with (names[x]);
    $display("%s %s %s", r[0], r[1], r[2]);
  end
endmodule

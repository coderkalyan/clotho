// 7.8.2: legal counterpart of string_index_int and string_exists_int.
module top;
  int a[string];
  string s;
  int i;
  initial begin
    s = "k";
    a[s] = 1;
    $display("%0d", a.exists(s));
  end
endmodule

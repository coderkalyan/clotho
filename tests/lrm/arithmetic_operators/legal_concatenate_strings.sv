// 11.4.12.2: legal twin of illegal_add_strings.
module test;
  string s, t, y;
  initial begin
    s = "ab";
    t = "cd";
    y = {s, t};
    $display("%s", y);
  end
endmodule

// `__FILE__ is a string literal (22.13), here with a name that is not empty. The
// format of the name depends on the tool, so it is not printed.
module t;
  string f, g;
  initial begin
    f = `__FILE__;
    g = {"<", `__FILE__, ">"};
    $display("%0d", f.len() > 0);
    $display("%0d", g == {"<", f, ">"});
    $display("%0d", $bits(`__FILE__) == 8 * f.len());
  end
endmodule

// atoreal() scans a real constant: digits, point, exponent and underscores.
module t;
  string s;
  initial begin
    s = "1.5";
    $display("point %f", s.atoreal());
    s = "12";
    $display("integer %f", s.atoreal());
    s = "1e3";
    $display("exponent %f", s.atoreal());
    s = "2.5E-1";
    $display("negative exponent %f", s.atoreal());
    s = "1_000.2_5";
    $display("underscores %f", s.atoreal());
    s = "3.25abc";
    $display("letter %f", s.atoreal());
    s = "1.5.2";
    $display("second point %f", s.atoreal());
  end
endmodule

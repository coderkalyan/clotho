// 21.3.4.3 with 7.8: an entry of an associative array is allocated when it is the
// target of an assignment. A failed match assigns nothing, so it allocates nothing;
// a successful one allocates the entry.
module scan_absent_entry;
  real m [int];
  integer code;
  initial begin
    code = $sscanf("abc", "%f", m[3]);
    $display("failed: %0d %0d", code, m.num());
    code = $sscanf("1.5", "%f", m[3]);
    $display("matched: %0d %0d %f", code, m.num(), m[3]);
  end
endmodule

// 21.3.4.3 with 6.19.4: an enumerated variable is a legal destination for a real
// number and takes the rounded value, as from a cast.
module scan_real_into_enum;
  typedef enum int {IDLE = 0, LOW = 2, HIGH = 3} level_t;
  level_t e;
  integer code;
  initial begin
    code = $sscanf("2.5", "%f", e);
    $display("%0d %s", code, e.name());
  end
endmodule

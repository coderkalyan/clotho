// 21.3.4.3: %d shall not be used with an unpacked structure.
module top;
  typedef struct { logic [3:0] hi; logic [7:0] lo; } pair_t;
  integer code;
  pair_t p;
  initial begin
    code = $sscanf("5", "%d", p);
    $display("%0d", code);
  end
endmodule

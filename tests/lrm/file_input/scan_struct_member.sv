// 21.3.4.3: a member of an unpacked structure as the destination. x and z digits are
// stored as such, and the member beside it keeps its value.
module top;
  typedef struct {
    int n;
    logic [3:0] f;
  } rec_t;
  integer code;
  rec_t r;
  initial begin
    r.n = 7;
    code = $sscanf("1z0x", "%b", r.f);
    $display("%0d %0d %b", code, r.n, r.f);
  end
endmodule

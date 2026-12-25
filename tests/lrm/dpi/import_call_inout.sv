// 35.6.1, H.7.7: an inout is copied in and out. memset writes only the 32 low bits, so the
// high ones show the value copied in. size_t is taken as 64 bits wide.
module t;
  import "DPI-C" function chandle memset(inout bit [63:0] d, input int c, input longint unsigned n);
  bit [63:0] v = 64'h11223344_55667788;
  logic [63:0] u = 64'h1x223344_55667788;
  initial begin
    void'(memset(v, 255, 4));
    $display("same type %h", v);
    void'(memset(u, 255, 4));
    $display("4-state actual %h", u);
  end
endmodule

// 20.9, 6.24.3: the definition of a bit-stream type is recursive, so dynamically
// sized members of a structure are counted at their present size.
module top;
  typedef struct {
    logic [3:0] a;
    int q [$];
    string s;
  } packet_t;
  packet_t p;
  initial begin
    p.a = 4'b1x00;
    p.q.push_back(3);
    p.q.push_back(1);
    p.s = "a";
    $display("full %0d %0d %0d", $countones(p), $countbits(p, '0), $countbits(p, 'x, 'z));
    p.q.delete();
    $display("queue empty %0d %0d", $countones(p), $countbits(p, '0));
  end
endmodule

// 8.5: a class enum name can be qualified with an instance name.
class Packet;
  typedef enum {ERR_OVERFLOW = 10, ERR_UNDERFLOW = 1123} kind_e;
  kind_e kind;
endclass

module top;
  int ERR_UNDERFLOW = 1;
  Packet p;
  initial begin
    p = new;
    $display("%0d %0d", p.ERR_OVERFLOW, p.ERR_UNDERFLOW);
    p.kind = p.ERR_UNDERFLOW;
    $display("%0d %0d", p.kind, ERR_UNDERFLOW);
  end
endmodule

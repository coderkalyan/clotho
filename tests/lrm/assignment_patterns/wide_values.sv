// 10.9.1, 10.9.2: items and keys work beyond 64 bits; -1 is sign-extended to the full width.
module top;
  struct packed { logic [99:0] h; logic [99:0] l; } p;
  logic [99:0] w [2];
  logic [199:0] v;
  initial begin
    p = '{l:1, h:-1};
    $display("members: %0d %0d", p.h === {100{1'b1}}, p.l === 100'd1);
    w = '{default:-1};
    $display("default: %0d %0d", w[0] === {100{1'b1}}, w[1] === {100{1'b1}});
    v = '{150:1, default:0};
    $display("bit 150: %0d", v === (200'd1 << 150));
  end
endmodule

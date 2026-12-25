// 7.2.1: arithmetic on a member stays within that member, and a 2-state member
// of a 4-state structure is converted to 2-state before it is used.
module t;
  struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } p;
  struct packed {
    logic [3:0] a;
    bit   [7:0] b;
  } m;

  initial begin
    p = 8'h1F;
    p.lo++;
    $display("increment %h", p);
    p.lo -= 4'h1;
    $display("decrement %h", p);
    m = 12'bxxxx_xx11_000x;
    $display("two-state member %h", m.b + 8'd1);
    $display("two-state select %h", m.b[7:4] + 4'd1);
    m.b = m.b + 8'd1;
    $display("written back %b", m);
  end
endmodule

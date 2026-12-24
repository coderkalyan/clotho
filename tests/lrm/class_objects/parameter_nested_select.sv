// 8.5, 7.2.1, 11.5.1, 11.5.2: a parameter read through a handle can be selected
// to any depth: bits of an array element and bits of a packed structure member.
class C;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } s_t;
  localparam logic [3:0] B[2] = '{4'b0101, 4'b1010};
  localparam s_t S = 8'ha5;
endclass

module top;
  C c;
  int i;
  initial begin
    c = new;
    i = 1;
    $display("element, part %b", c.B[i][3:2]);
    $display("element, bit %b", c.B[i][i]);
    i = 2;
    $display("member, part %b", c.S.a[3:2]);
    $display("member, bit %b %b", c.S.a[i], c.S.b[i]);
  end
endmodule

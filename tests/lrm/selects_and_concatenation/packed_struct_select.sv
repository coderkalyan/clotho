// 11.5.1, 7.2.1: a packed structure of n bits is selected from as a packed
// array [n-1:0], across member boundaries, and a member by its own range.
module t;
  struct packed {
    logic [7:0] a;
    logic [3:0] b;
    logic [3:0] c;
  } s;
  int i = 12;
  initial begin
    s = 16'hABCD;
    $display("part %h", s[13:6]);
    $display("bit %b", s[i]);
    $display("member %h", s.a[3:0]);
    s[7:4] = 4'h2;
    $display("write %h", s.b);
  end
endmodule

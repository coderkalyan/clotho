// 23.6: member, bit and element selects follow a path; an element select may vary.
module leaf;
  struct packed {
    logic [7:0] f;
    logic [7:0] g;
  } s = 16'ha53c;
  logic [7:0] v = 8'h08;
  logic [7:0] mem [0:3] = '{8'h10, 8'h21, 8'h32, 8'h43};
endmodule

module top;
  int i = 2;
  leaf u();

  initial begin
    #1;
    $display("constant bit %b", u.v[3]);
    $display("member %h", u.s.g);
    $display("part of a member %h", u.s.f[7:4]);
    $display("element %h", u.mem[i]);
    $display("part of an element %h", u.mem[i + 1][3:0]);
  end
endmodule

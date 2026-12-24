// 9.4.2: a packed structure is integral, so singular (6.4), and may be an event
// expression as a whole. An event on one member is a change of that member only.
module top;
  struct packed {
    logic [3:0] a;
    logic [3:0] b;
  } s = '0;
  string whole, member;

  always @(s) whole = {whole, $sformatf(" %0d", $time)};
  always @(s.a) member = {member, $sformatf(" %0d", $time)};

  initial begin
    #1 s.b = 1;
    #1 s.a = 2;
    #1 $display("whole structure:%s", whole);
    $display("member a:%s", member);
  end
endmodule

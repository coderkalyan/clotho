// 10.6.2 (ruling): a packed structure member is part of a variable.
module top;
  struct packed { logic [3:0] f, g; } s;
  initial begin
    force s.f = 4'd1;
  end
endmodule

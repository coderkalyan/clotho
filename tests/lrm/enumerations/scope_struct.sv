// 6.19, 23.9: a structure is no scope, so the members of an enumeration declared for one of
// its fields belong to the scope around it.
module top;
  struct {
    enum {LOW, HIGH} level;
    int n;
  } s;
  initial begin
    s.level = HIGH;
    $display("%s %0d", s.level.name(), HIGH);
  end
endmodule

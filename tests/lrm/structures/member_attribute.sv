// 7.2 (Syntax 7-1): a member declaration can carry attribute instances.
module t;
  struct {
    (* keep *) int a;
    (* keep = 1, note = "b" *) int b;
  } s;

  initial begin
    s.a = 1;
    s.b = 2;
    $display("%0d %0d", s.a, s.b);
  end
endmodule

module test;
  typedef union tagged { int Num; string Text; } u_t;
  u_t u, w;

  initial begin
    u = tagged Text "hello";
    w = u;
    u = tagged Num 5;
    $display("u %0d w %s", u.Num, w.Text);
    u = tagged Text "bye";
    $display("u %s w %s", u.Text, w.Text);
  end
endmodule

// An unpacked struct type declared in a module is a different type in each instance.
module sub();
  typedef struct {int A;} t_5;
  t_5 v5;
endmodule
module top;
  sub s1 ();
  sub s2 ();
  initial begin
    s1.v5 = s2.v5;
    $display("done");
  end
endmodule

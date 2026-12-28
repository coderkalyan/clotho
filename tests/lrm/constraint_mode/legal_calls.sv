// The legal counterpart of value_of_named_set, value_of_unnamed_set, of_variable and,
// in random_variables_and_randomize, illegal_constraint_mode_query_object and
// illegal_constraint_mode_unknown. The class and module are the same,
// and each call form is used as 18.9 allows.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    ok = 0;
    a.c.constraint_mode(0);
    ok = a.c.constraint_mode();
    $display("%0d", ok);
    a.constraint_mode(1);
    if (a.c.constraint_mode()) ok = 1;
    $display("%0d", ok);
    $finish;
  end
endmodule

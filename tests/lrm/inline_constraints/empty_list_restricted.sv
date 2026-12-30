// Empty parentheses after with are an identifier list that lists nothing, so a name of
// the object's is left to the scope of the call (18.7, syntax 18-10).
module t;
  class C;
    rand int x;
  endclass
  C o = new;
  int ret;
  task run(int x);
    ret = o.randomize() with () { x == 3; };
    $display("%0d %0d", ret, o.x);
  endtask
  initial run(77);
endmodule

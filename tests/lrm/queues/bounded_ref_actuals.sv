// 7.10.5, 13.5.2, 6.22.2(e): queues with any bound can be passed to an unbounded ref
// formal. The formal is the variable of the caller, so each write through it keeps to
// the bound of that variable, with a warning when elements are discarded.
module top;
  typedef struct {
    int n;
    int list[$:1];
  } rec_t;

  class Holder;
    int list[$:2];
  endclass

  int plain[$:2];
  int unlimited[$];
  int passed[$:2];
  int whole[$:2];
  rec_t s;
  Holder h;
  int r[$];

  function automatic void push_four(ref int f[$]);
    for (int i = 1; i <= 4; i++) f.push_back(i);
  endfunction

  function automatic void pass_on(ref int f[$]);
    push_four(f);
  endfunction

  function automatic void assign_five(ref int f[$]);
    f = {5, 6, 7, 8, 9};
  endfunction

  function void show(string tag);
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    push_four(plain);
    r = plain;
    show("variable");
    push_four(unlimited);
    r = unlimited;
    show("unbounded");
    push_four(s.list);
    r = s.list;
    show("struct member");
    h = new;
    push_four(h.list);
    r = h.list;
    show("class property");
    pass_on(passed);
    r = passed;
    show("passed on");
    assign_five(whole);
    r = whole;
    show("assigned");
  end
endmodule

// 19.7: an option is assigned in the instance a handle refers to, whatever kind of
// variable holds the handle. a is covered and b is not.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { bins o = {1}; }
  endgroup
  class box;
    cg h;
  endclass
  cg arr[2];
  cg g;
  box obj;
  function automatic void set(cg h);
    h.a.option.weight = 9;
  endfunction
  initial begin
    arr[0] = new;
    arr[1] = new;
    g = new;
    obj = new;
    obj.h = new;
    x = 0;
    arr[0].sample();
    arr[1].sample();
    g.sample();
    obj.h.sample();
    arr[1].a.option.weight = 3;
    $display("array element: %0.2f", arr[1].get_inst_coverage());
    $display("other element: %0.2f", arr[0].get_inst_coverage());
    obj.h.a.option.weight = 4;
    $display("class property: %0.2f", obj.h.get_inst_coverage());
    set(g);
    $display("function argument: %0.2f", g.get_inst_coverage());
  end
endmodule

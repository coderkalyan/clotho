// A ref argument follows the variable that the actual denoted when new was
// executed, whatever kind of variable it is. In each case that variable
// becomes 2, and the one the actual would denote later becomes 1.
module top;
  class C;
    bit [1:0] m;
  endclass
  typedef struct { int pad; bit [1:0] m; } st_t;
  bit [1:0] arr [2];
  int i;
  C first, second, o;
  st_t st;
  bit [1:0] qu [$];
  covergroup cg (ref bit [1:0] r);
    is1: coverpoint r { bins b = {1}; }
    is2: coverpoint r { bins b = {2}; }
  endgroup
  cg c;
  initial begin
    i = 1;
    c = new(arr[i]);
    i = 0;
    arr[0] = 1;
    arr[1] = 2;
    c.sample();
    $display("array element: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());

    first = new;
    second = new;
    o = first;
    c = new(o.m);
    o = second;
    first.m = 2;
    second.m = 1;
    c.sample();
    $display("property:      1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());

    st.m = 1;
    c = new(st.m);
    st.m = 2;
    c.sample();
    $display("struct member: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());

    qu.push_back(0);
    c = new(qu[0]);
    qu.push_front(0);
    qu[0] = 1;
    qu[1] = 2;
    c.sample();
    $display("queue element: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
  end
endmodule

// 8.9, 9.4.5: a static property is a variable of its class, so it takes a timed nonblocking
// update however it is named, also through a null handle.
module top;
  class K;
    static string name;
    static int list [$];
    static int count;
  endclass
  K h;
  string t = "a";
  int r [$] = '{1, 2};
  initial begin
    K::name <= #1 t;
    h.list <= #1 r;
    h.count <= #1 7;
    K::name <= #3 "b";
    t = "z";
    r = '{9};
    #2 $display("%s %p %0d", K::name, K::list, K::count);
    #2 $display("%s", K::name);
  end
endmodule

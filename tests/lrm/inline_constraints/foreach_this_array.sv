// The array of a foreach can be qualified by this, and is then the object's, also in a
// restricted block that does not list it (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [2:0] x;
    int arr[3] = '{4, 5, 6};
  endclass

  class Caller;
    int arr[2] = '{6, 7};

    function int run(C c);
      return c.randomize() with (x) {
        x inside {[4:7]};
        foreach (this.arr[i]) x != this.arr[i];
      };
    endfunction
  endclass

  C c;
  Caller caller;
  int ret;

  initial begin
    c = new;
    caller = new;
    ret = caller.run(c);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule

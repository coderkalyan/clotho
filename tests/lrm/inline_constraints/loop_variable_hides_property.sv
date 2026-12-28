// The loop variable of a foreach hides a property of the object with the same name, also if
// the identifier list has that name. this.i is the property and local::i is the caller's
// (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [15:0] arr[3];
    int i = 1;
  endclass

  class Caller;
    int i = 5;

    function void run(C c);
      int ret;
      ret = c.randomize() with { foreach (arr[i]) arr[i] == i + 10; };
      $display("unrestricted: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);
      ret = c.randomize() with (arr, i) { foreach (arr[i]) arr[i] == i + 20; };
      $display("restricted: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);
      ret = c.randomize() with { foreach (arr[i]) arr[i] == 100 * this.i + 10 * local::i + i; };
      $display("qualified: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);
    endfunction
  endclass

  C c;
  Caller caller;

  initial begin
    c = new;
    caller = new;
    caller.run(c);
  end
endmodule

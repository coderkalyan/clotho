// The array of a foreach is looked up like any other name: in the object first, or in the
// caller if a restricted block does not list it (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [15:0] arr[3];
    rand bit [1:0] x;
  endclass

  C c;
  int arr[2] = '{0, 2};
  int ret;
  bit seen[4];
  bit ok;

  initial begin
    c = new;
    ret = c.randomize() with { foreach (arr[i]) arr[i] == i + 10; };
    $display("object: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);

    ok = 1;
    repeat (1000) begin
      ret = c.randomize() with (x) { foreach (arr[i]) x != arr[i]; };
      if (ret != 1) ok = 0;
      seen[c.x] = 1;
    end
    $write("caller: %0d, x:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule

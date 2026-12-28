// local:: can qualify the array of a foreach. The loop then covers the caller's array, also
// if the object has an array of that name with another size (18.5.7.1, 18.7.1).
module t;
  class C;
    rand bit [2:0] x;
    int arr[2] = '{6, 7};
  endclass

  C c;
  int arr[3] = '{4, 5, 6};
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with {
      x inside {[4:7]};
      foreach (local::arr[i]) x != local::arr[i];
    };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule

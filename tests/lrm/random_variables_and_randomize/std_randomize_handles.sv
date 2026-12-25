// 18.12: std::randomize() behaves as a class randomize method on the variables of
// the scope. A class handle argument, or an array of handles, has the objects
// randomized; the handles and the nonrandom properties keep their values. The
// values come from the thread's generator (18.14.2), so an object's own RNG does
// not move. A correct simulator fails with probability below 4 * 2**-640.
class Item;
  rand int v;
  int plain = 3;
endclass

module top;
  Item one = new;
  Item arr [3];
  Item held_one, held_arr [3];
  int ok, old_one, old_arr [3];
  bit changed_one;
  bit [2:0] changed_arr;
  int expect_one, expect_arr, first;

  initial begin
    foreach (arr[i]) arr[i] = new;
    held_one = one;
    held_arr = arr;

    repeat (20) begin
      old_one = one.v;
      ok += std::randomize(one);
      if (one.v != old_one) changed_one = 1;
    end
    $display("single: ok=%0d changed=%0d same=%0d plain=%0d", ok, changed_one,
             one == held_one, one.plain);

    ok = 0;
    repeat (20) begin
      foreach (arr[i]) old_arr[i] = arr[i].v;
      ok += std::randomize(arr);
      foreach (arr[i]) if (arr[i].v != old_arr[i]) changed_arr[i] = 1;
    end
    $display("array: ok=%0d changed=%b same=%0d plain=%0d %0d %0d", ok,
             changed_arr, arr == held_arr, arr[0].plain, arr[1].plain,
             arr[2].plain);

    one.srandom(5);
    void'(one.randomize());
    expect_one = one.v;
    arr[2].srandom(6);
    void'(arr[2].randomize());
    expect_arr = arr[2].v;
    one.srandom(5);
    arr[2].srandom(6);
    void'(std::randomize(one));
    void'(std::randomize(arr));
    void'(one.randomize());
    void'(arr[2].randomize());
    $display("object rng: %0d %0d", one.v == expect_one, arr[2].v == expect_arr);

    process::self().srandom(9);
    void'(std::randomize(one));
    first = one.v;
    process::self().srandom(9);
    void'(std::randomize(one));
    $display("thread rng: %0d", one.v == first);
  end
endmodule

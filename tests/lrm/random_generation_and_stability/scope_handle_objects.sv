// 18.12, 18.6.2, 18.5.8, 18.4.2: std::randomize() behaves as a class randomize
// method on the variables of the scope. An object behind a handle argument has its
// hooks called and is taken once however many arguments reach it, a null handle is
// left alone, and an array of handles has its objects randomized with the thread's
// generator (18.14.2). A correct simulator fails with probability below
// 3 * 2**-640.
class Item;
  rand int v;
  randc bit [3:0] c;
  int plain = 3;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

// No randc variable, whose use of the generator the LRM leaves open.
class Plain;
  rand int v;
endclass

module top;
  Item one = new;
  Item x, y, none;
  Item arr [3];
  Item held_arr [3];
  Plain plain [3];
  int ok, old_arr [3];
  bit [2:0] changed_arr;
  bit [15:0] seen;
  int expected, first;

  initial begin
    foreach (arr[i]) arr[i] = new;
    held_arr = arr;

    ok = std::randomize(one);
    $display("hooks: ok=%0d pre=%0d post=%0d plain=%0d", ok, one.pre, one.post,
             one.plain);

    ok = std::randomize(none);
    $display("null: ok=%0d null=%0d", ok, none == null);

    x = new;
    y = x;
    ok = 0;
    repeat (16) begin
      ok += std::randomize(x, y);
      seen[x.c] = 1;
    end
    $display("twice: ok=%0d seen=%h pre=%0d post=%0d", ok, seen, x.pre, x.post);

    ok = 0;
    repeat (20) begin
      foreach (arr[i]) old_arr[i] = arr[i].v;
      ok += std::randomize(arr);
      foreach (arr[i]) if (arr[i].v != old_arr[i]) changed_arr[i] = 1;
    end
    $display("array: ok=%0d changed=%b same=%0d pre=%0d %0d %0d", ok, changed_arr,
             arr == held_arr, arr[0].pre, arr[1].pre, arr[2].pre);

    foreach (plain[i]) plain[i] = new;
    plain[2].srandom(6);
    void'(plain[2].randomize());
    expected = plain[2].v;
    plain[2].srandom(6);
    void'(std::randomize(plain));
    void'(plain[2].randomize());
    $display("object rng: %0d", plain[2].v == expected);

    process::self().srandom(9);
    void'(std::randomize(plain));
    first = plain[0].v;
    process::self().srandom(9);
    void'(std::randomize(plain));
    $display("thread rng: %0d", plain[0].v == first);
  end
endmodule

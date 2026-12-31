// A foreach whose array is found through the size of a random array is expanded once that size
// is chosen, so it constrains the elements of the array that the new size finds (18.4,
// 18.5.7.1). That holds whether the size is read with `$size` or `size()`, for a loop inside a
// loop, and for one in an inline block, whatever size the array had before the call.
module t;
  class S;
    int q[$];
  endclass

  // The loop is over h[a.size()-1], whose values are the elements of x that it constrains:
  // x[0] with one element of a, and x[0] and x[1] with two.
  class Base;
    S h[2];
    int g[1];
    rand bit a[];
    rand bit [2:0] x[2];
    constraint sizes { a.size() inside {[1:2]}; }
    function new;
      foreach (h[k]) h[k] = new;
      h[0].q = {0};
      h[1].q = {0, 1};
    endfunction
  endclass

  class Member extends Base;
    constraint each { foreach (h[$size(a)-1].q[i]) x[h[$size(a)-1].q[i]] inside {1, 2}; }
  endclass

  class Method extends Base;
    constraint each { foreach (h[a.size()-1].q[i]) x[h[a.size()-1].q[i]] == 5; }
  endclass

  class Nested extends Base;
    constraint each {
      foreach (g[k]) {
        foreach (h[$size(a)-1].q[i]) x[h[$size(a)-1].q[i]] > 5;
      }
    }
  endclass

  Member member;
  Method method;
  Nested nested;
  Base inline_call;

  // Whether the call succeeded and `ok` holds for each element that the loop constrains.
  int wrong[4], two[4];

  initial begin
    member = new;
    method = new;
    nested = new;
    inline_call = new;
    for (int n = 0; n < 200; n++) begin
      // The size before the call: none, one or two elements.
      member.a = new[n % 3];
      method.a = new[n % 3];
      nested.a = new[n % 3];
      inline_call.a = new[n % 3];
      if (member.randomize() != 1) wrong[0]++;
      else foreach (member.h[member.a.size()-1].q[i])
        if (!(member.x[i] inside {1, 2})) wrong[0]++;
      if (method.randomize() != 1) wrong[1]++;
      else foreach (method.h[method.a.size()-1].q[i]) if (method.x[i] != 5) wrong[1]++;
      if (nested.randomize() != 1) wrong[2]++;
      else foreach (nested.h[nested.a.size()-1].q[i]) if (nested.x[i] <= 5) wrong[2]++;
      if (inline_call.randomize() with {
            foreach (h[$size(a)-1].q[i]) x[h[$size(a)-1].q[i]] < 2;
          } != 1) wrong[3]++;
      else foreach (inline_call.h[inline_call.a.size()-1].q[i])
        if (inline_call.x[i] >= 2) wrong[3]++;
      two[0] += member.a.size() == 2;
      two[1] += method.a.size() == 2;
      two[2] += nested.a.size() == 2;
      two[3] += inline_call.a.size() == 2;
    end
    $display("broken: %0d %0d %0d %0d", wrong[0], wrong[1], wrong[2], wrong[3]);
    $display("both sizes: %0d %0d %0d %0d", two[0] > 0 && two[0] < 200, two[1] > 0 && two[1] < 200,
             two[2] > 0 && two[2] < 200, two[3] > 0 && two[3] < 200);
  end
endmodule

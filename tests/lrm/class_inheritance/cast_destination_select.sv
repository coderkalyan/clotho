// 6.24.2, 8.16, 7.8.7: the destination may be any part of a variable that can be
// assigned; its index is evaluated once, and a failed cast leaves it alone.
module t;
  class Base;
  endclass

  class Derived extends Base;
    int v = 6;
  endclass

  class Holder;
    Derived d;
  endclass

  typedef struct {
    int n;
    Derived d;
  } rec_t;

  int calls = 0;

  function automatic int position();
    calls = calls + 1;
    return 1;
  endfunction

  initial begin
    Base b;
    Base other;
    Derived made;
    Derived list [3];
    Derived queue [$];
    Derived map [string];
    Holder h;
    rec_t r;
    int index;
    int ok;

    made = new;
    b = made;
    other = new;
    index = 1;
    ok = $cast(list[index + 1], b);
    $display("element: %0d same %0d others null %0d %0d", ok, list[2] == made,
             list[0] == null, list[1] == null);

    h = new;
    ok = $cast(h.d, b);
    $display("property: %0d same %0d", ok, h.d == made);

    r.n = 5;
    ok = $cast(r.d, b);
    $display("struct member: %0d same %0d n %0d", ok, r.d == made, r.n);

    queue.push_back(null);
    queue.push_back(null);
    ok = $cast(queue[1], b);
    $display("queue element: %0d same %0d other null %0d", ok, queue[1] == made,
             queue[0] == null);

    ok = $cast(map["new"], b);
    $display("new associative element: %0d entries %0d", ok, map.num());
    $display("its object: same %0d", map["new"] == made);

    ok = $cast(list[position()], b);
    $display("index function: %0d same %0d calls %0d", ok, list[1] == made, calls);

    ok = $cast(queue[1], other);
    $display("failed: %0d same %0d", ok, queue[1] == made);
  end
endmodule

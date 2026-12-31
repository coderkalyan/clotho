// An index or a key with x bits, and a bit of a four-state vector outside it, are x values, which
// fail the call also in a soft constraint (18.3, 11.5.1).
module t;
  class H;
    bit [7:0] v = 3;
  endclass
  class C;
    rand bit [7:0] x;
    rand bit [3:0] r[4];
    int arr[4];
    int da[] = '{1, 2};
    int q[$] = '{1, 2};
    int assoc[logic [3:0]];
    H h[2];
    logic [1:0] li;
    logic [3:0] key = 4'b1x00;
    logic [7:0] four = 8'hff;
    int k = 8;
    constraint fixed_array { soft x == arr[li]; }
    constraint dynamic_array { soft x == da[li]; }
    constraint queue { soft x == q[li]; }
    constraint handles { soft x == h[li].v; }
    constraint associative { soft x == assoc[key]; }
    constraint random_element { soft r[li] == 1; }
    constraint vector_bit { soft x == four[k]; }
  endclass

  C c;

  task automatic only(string name);
    c.fixed_array.constraint_mode(name == "fixed");
    c.dynamic_array.constraint_mode(name == "dynamic");
    c.queue.constraint_mode(name == "queue");
    c.handles.constraint_mode(name == "handles");
    c.associative.constraint_mode(name == "associative");
    c.random_element.constraint_mode(name == "random");
    c.vector_bit.constraint_mode(name == "bit");
    c.x = 9;
    $display("%s %0d %0d", name, c.randomize(), c.x);
  endtask

  initial begin
    c = new;
    only("fixed");
    only("dynamic");
    only("queue");
    only("handles");
    only("associative");
    only("random");
    only("bit");
  end
endmodule

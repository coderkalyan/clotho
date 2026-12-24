// A process waits on an automatic variable that a sibling writes: one declared
// in the fork, one of the task around it with two calls alive, and a struct
// member, an array element and an event declared in the fork.
module m;
  typedef struct { int a; int b; } pair_t;
  task automatic t(string id, int d);
    int n;
    fork
      wait (n == d);
      begin
        #d n = d;
        #10;
      end
    join_any
    $display("%0d task variable %s: %0d", $time, id, n);
  endtask
  initial begin
    fork
      automatic int n = 0;
      begin
        wait (n == 2);
        $display("%0d fork variable: %0d", $time, n);
      end
      begin
        #1 n = 1;
        #1 n = 2;
      end
    join
    fork
      t("a", 1);
      t("b", 2);
    join
    fork
      automatic pair_t p;
      automatic int arr[2];
      automatic event e;
      begin
        wait (p.b == 2);
        $display("%0d fork struct member: %0d", $time, p.b);
      end
      begin
        wait (arr[1] == 3);
        $display("%0d fork array element: %0d", $time, arr[1]);
      end
      begin
        wait (e.triggered);
        $display("%0d fork event", $time);
      end
      begin
        #1 p.b = 2;
        #1 arr[1] = 3;
        #1 ->e;
      end
    join
  end
endmodule

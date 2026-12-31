// The order in the source gives the priority of soft constraints in constraint sets, whether or not
// they read elements of an array with a random size, and whichever array they read (18.5.13.1,
// 18.5.7.1; question 2 of random-array-size). The sizes are fixed by hard constraints.
module t;
  class C;
    rand bit [3:0] a[];
    rand bit [3:0] q[$];
    rand bit [3:0] u, x, y, z, w;
    bit m;
    constraint sizes { a.size() == 4; q.size() == 4; }
    constraint c {
      if (m) {
        soft u == 1;             // dropped for u == a[0] in the second set
        soft x == a[0];          // dropped for the two after it
        soft x == 3;
        soft a[0] == 5;
        soft y == 3;             // dropped for the two after it
        soft y == a[1];
        soft a[1] == 6;
        soft q[2] == 9;          // dropped for a[2] == 1 and a[2] == q[2]
        soft a[2] == 1;
        soft a[3] == 1;          // dropped for q[3] == 9 and a[3] == q[3]
        soft q[3] == 9;
      }
      m -> {
        soft u == a[0];
        soft a[2] == q[2];
        soft a[3] == q[3];
        soft z == q[0];          // dropped for the two after it
        soft q[0] == 7;
        soft z dist {4 := 1};
        soft w == 2;             // dropped for the two after it
        soft w == q[1];
        soft q[1] dist {8 := 1};
      }
    }
  endclass

  C c;
  bit failed;
  bit wrong_u, wrong_x, wrong_y, wrong_z, wrong_w, wrong_a, wrong_q;

  initial begin
    c = new;
    c.m = 1;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      else begin
        if (c.u != 5) wrong_u = 1;
        if (c.x != 3) wrong_x = 1;
        if (c.y != 6) wrong_y = 1;
        if (c.z != 4) wrong_z = 1;
        if (c.w != 8) wrong_w = 1;
        if (c.a[0] != 5 || c.a[1] != 6 || c.a[2] != 1 || c.a[3] != 9) wrong_a = 1;
        if (c.q[0] != 7 || c.q[1] != 8 || c.q[2] != 1 || c.q[3] != 9) wrong_q = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("wrong u: %0d", wrong_u);
    $display("wrong x: %0d", wrong_x);
    $display("wrong y: %0d", wrong_y);
    $display("wrong z: %0d", wrong_z);
    $display("wrong w: %0d", wrong_w);
    $display("wrong a: %0d", wrong_a);
    $display("wrong q: %0d", wrong_q);
  end
endmodule

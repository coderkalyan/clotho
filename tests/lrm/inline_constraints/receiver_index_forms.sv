// local:: followed by the receiver of the call names the object randomized, where the indexes of
// the two are equal constants or the same variables under the same operations (18.7.1).
module t;
  class C;
    rand bit [7:0] x, y;
  endclass

  typedef struct { int a; string b; } key_t;
  localparam key_t KEY = '{1, "k"};
  parameter string NAME = "a";

  C aa[string], by_key[key_t], by_int[int], arr[2], q[$];
  string s = "a";
  int i = 1;
  int idx[2] = '{0, 1};

  class Holder;
    int k = 1;
    C ba[2];
    int failed;
    function void run(C c);
      ba[1] = c;
      void'(ba[this.k].randomize() with { x == local::ba[k].y; });
      failed += c.x != c.y;
      void'(ba[this.k + 0].randomize() with { x == local::ba[k + 0].y; });
      failed += c.x != c.y;
    endfunction
  endclass
  Holder h = new;
  int bad;

  initial begin
    aa["a"] = new;
    by_key[KEY] = new;
    by_int[2] = new;
    arr[0] = new;
    arr[1] = new;
    q.push_back(arr[0]);
    repeat (20) begin
      void'(aa["a"].randomize() with { x == local::aa["a"].y; });
      bad += aa["a"].x != aa["a"].y;
      void'(aa[NAME].randomize() with { x == local::aa[NAME].y; });
      bad += aa["a"].x != aa["a"].y;
      void'(aa[s].randomize() with { x == local::aa[s].y; });
      bad += aa["a"].x != aa["a"].y;
      void'(by_key[KEY].randomize() with { x == local::by_key[KEY].y; });
      bad += by_key[KEY].x != by_key[KEY].y;
      void'(by_int[$clog2(4)].randomize() with { x == local::by_int[2].y; });
      bad += by_int[2].x != by_int[2].y;
      void'(arr[$size(arr) - 1].randomize() with { x == local::arr[$size(arr) - 1].y; });
      bad += arr[1].x != arr[1].y;
      void'(q[q.size() - 1].randomize() with { x == local::q[q.size() - 1].y; });
      bad += q[0].x != q[0].y;
      void'(arr[$unsigned(i)].randomize() with { x == local::arr[$unsigned(i)].y; });
      bad += arr[1].x != arr[1].y;
      // One variable however it is spelled, also under operators and inside another index.
      void'(arr[t.i].randomize() with { x == local::arr[i].y; });
      bad += arr[1].x != arr[1].y;
      void'(arr[i + 0].randomize() with { x == local::arr[t.i + 0].y; });
      bad += arr[1].x != arr[1].y;
      void'(arr[idx[t.i]].randomize() with { x == local::arr[idx[i]].y; });
      bad += arr[1].x != arr[1].y;
      h.run(arr[1]);
      bad += h.failed;
      void'(arr[$signed(i)].randomize() with { x == local::arr[$signed(i)].y; });
      bad += arr[1].x != arr[1].y;
    end
    $display("%0d", bad);
  end
endmodule

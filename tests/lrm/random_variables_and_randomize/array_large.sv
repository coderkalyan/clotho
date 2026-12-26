// 18.4, 18.14: the elements of a rand array of any size are drawn from each
// dimension's lowest index up, the last dimension fastest, so arrays of as many
// elements take the same values from one seed, whatever their shape.
typedef enum { RED, GREEN, BLUE, BLACK, WHITE } color_e;

class Leaf;
  rand int v;
endclass

class Flat;
  rand int a[60];
  rand color_e c[4096];
  rand Leaf l[40];
  function new();
    foreach (l[i]) l[i] = new;
  endfunction
endclass

class Shaped;
  rand int a[1:3][4:0][0:3];
  rand color_e c[64][64];
  rand Leaf l[8][5];
  function new();
    foreach (l[i, j]) l[i][j] = new;
  endfunction
endclass

module top;
  Flat f = new;
  Shaped s = new;
  int flat[50], shaped[5][10];
  int bad, k, ok;
  int seen[color_e];

  initial begin
    f.srandom(3);
    s.srandom(3);
    ok = f.randomize();
    ok += s.randomize();
    $display("ok=%0d", ok);

    k = 0;
    for (int i = 1; i <= 3; i++)
      for (int j = 0; j <= 4; j++)
        for (int m = 0; m <= 3; m++) bad += s.a[i][j][m] !== f.a[k++];
    $display("int differ=%0d", bad);

    foreach (f.c[i]) begin
      bad += s.c[i / 64][i % 64] !== f.c[i];
      seen[f.c[i]]++;
    end
    $display("enum differ=%0d names=%0d", bad, seen.num());

    foreach (f.l[i]) bad += s.l[i / 5][i % 5].v !== f.l[i].v;
    $display("handle differ=%0d drawn=%b", bad, f.l[0].v != f.l[39].v);

    process::self().srandom(3);
    ok = std::randomize(flat);
    process::self().srandom(3);
    ok += std::randomize(shaped);
    foreach (flat[i]) bad += shaped[i / 10][i % 10] !== flat[i];
    $display("ok=%0d scope differ=%0d drawn=%b", ok, bad, flat[0] != flat[49]);
  end
endmodule

// Blocks past the 64th have modes of their own (LRM 18.9). Every block c_k forces the bit b_k; blocks
// c0, c63, c64 and c69 are turned off, and d_k then holds b_k at 0 for each of them. A d_k contradicts
// c_k while c_k is on, so randomize() fails once c64 is turned back on.
class A;
  rand bit b0;
  rand bit b1;
  rand bit b2;
  rand bit b3;
  rand bit b4;
  rand bit b5;
  rand bit b6;
  rand bit b7;
  rand bit b8;
  rand bit b9;
  rand bit b10;
  rand bit b11;
  rand bit b12;
  rand bit b13;
  rand bit b14;
  rand bit b15;
  rand bit b16;
  rand bit b17;
  rand bit b18;
  rand bit b19;
  rand bit b20;
  rand bit b21;
  rand bit b22;
  rand bit b23;
  rand bit b24;
  rand bit b25;
  rand bit b26;
  rand bit b27;
  rand bit b28;
  rand bit b29;
  rand bit b30;
  rand bit b31;
  rand bit b32;
  rand bit b33;
  rand bit b34;
  rand bit b35;
  rand bit b36;
  rand bit b37;
  rand bit b38;
  rand bit b39;
  rand bit b40;
  rand bit b41;
  rand bit b42;
  rand bit b43;
  rand bit b44;
  rand bit b45;
  rand bit b46;
  rand bit b47;
  rand bit b48;
  rand bit b49;
  rand bit b50;
  rand bit b51;
  rand bit b52;
  rand bit b53;
  rand bit b54;
  rand bit b55;
  rand bit b56;
  rand bit b57;
  rand bit b58;
  rand bit b59;
  rand bit b60;
  rand bit b61;
  rand bit b62;
  rand bit b63;
  rand bit b64;
  rand bit b65;
  rand bit b66;
  rand bit b67;
  rand bit b68;
  rand bit b69;
  constraint c0 { b0 == 1; }
  constraint c1 { b1 == 1; }
  constraint c2 { b2 == 1; }
  constraint c3 { b3 == 1; }
  constraint c4 { b4 == 1; }
  constraint c5 { b5 == 1; }
  constraint c6 { b6 == 1; }
  constraint c7 { b7 == 1; }
  constraint c8 { b8 == 1; }
  constraint c9 { b9 == 1; }
  constraint c10 { b10 == 1; }
  constraint c11 { b11 == 1; }
  constraint c12 { b12 == 1; }
  constraint c13 { b13 == 1; }
  constraint c14 { b14 == 1; }
  constraint c15 { b15 == 1; }
  constraint c16 { b16 == 1; }
  constraint c17 { b17 == 1; }
  constraint c18 { b18 == 1; }
  constraint c19 { b19 == 1; }
  constraint c20 { b20 == 1; }
  constraint c21 { b21 == 1; }
  constraint c22 { b22 == 1; }
  constraint c23 { b23 == 1; }
  constraint c24 { b24 == 1; }
  constraint c25 { b25 == 1; }
  constraint c26 { b26 == 1; }
  constraint c27 { b27 == 1; }
  constraint c28 { b28 == 1; }
  constraint c29 { b29 == 1; }
  constraint c30 { b30 == 1; }
  constraint c31 { b31 == 1; }
  constraint c32 { b32 == 1; }
  constraint c33 { b33 == 1; }
  constraint c34 { b34 == 1; }
  constraint c35 { b35 == 1; }
  constraint c36 { b36 == 1; }
  constraint c37 { b37 == 1; }
  constraint c38 { b38 == 1; }
  constraint c39 { b39 == 1; }
  constraint c40 { b40 == 1; }
  constraint c41 { b41 == 1; }
  constraint c42 { b42 == 1; }
  constraint c43 { b43 == 1; }
  constraint c44 { b44 == 1; }
  constraint c45 { b45 == 1; }
  constraint c46 { b46 == 1; }
  constraint c47 { b47 == 1; }
  constraint c48 { b48 == 1; }
  constraint c49 { b49 == 1; }
  constraint c50 { b50 == 1; }
  constraint c51 { b51 == 1; }
  constraint c52 { b52 == 1; }
  constraint c53 { b53 == 1; }
  constraint c54 { b54 == 1; }
  constraint c55 { b55 == 1; }
  constraint c56 { b56 == 1; }
  constraint c57 { b57 == 1; }
  constraint c58 { b58 == 1; }
  constraint c59 { b59 == 1; }
  constraint c60 { b60 == 1; }
  constraint c61 { b61 == 1; }
  constraint c62 { b62 == 1; }
  constraint c63 { b63 == 1; }
  constraint c64 { b64 == 1; }
  constraint c65 { b65 == 1; }
  constraint c66 { b66 == 1; }
  constraint c67 { b67 == 1; }
  constraint c68 { b68 == 1; }
  constraint c69 { b69 == 1; }
  constraint d0 { b0 == 0; }
  constraint d63 { b63 == 0; }
  constraint d64 { b64 == 0; }
  constraint d69 { b69 == 0; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.c0.constraint_mode(0);
    a.c63.constraint_mode(0);
    a.c64.constraint_mode(0);
    a.c69.constraint_mode(0);
    ok = a.randomize();
    $display("%0d", ok);
    $display("%0d %0d %0d %0d", a.b0, a.b63, a.b64, a.b69);
    $display("%0d %0d %0d %0d", a.b1, a.b62, a.b65, a.b68);
    $display("%0d %0d %0d %0d", a.b5, a.b31, a.c5.constraint_mode(), a.c31.constraint_mode());
    $display("%0d %0d %0d %0d", a.c0.constraint_mode(), a.c63.constraint_mode(), a.c64.constraint_mode(), a.c69.constraint_mode());
    a.c64.constraint_mode(1);
    ok = a.randomize();
    $display("%0d", ok);
    $display("%0d %0d", a.c1.constraint_mode(), a.c0.constraint_mode());
    $finish;
  end
endmodule
